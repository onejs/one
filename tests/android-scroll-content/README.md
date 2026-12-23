# Android scroll content check

Run `tests/android-scroll-content/run.sh` with a JDK installed.

It compiles the actual `PeachScrollContent` and `PeachEdgeFade` over JVM stubs of Android's scroll views, which measure their content as Android's do. A box that scrolls both ways, a vertical scroll view around a sideways one, has to scroll exactly as far as css hides on each axis, in the same views as its content comes to overflow and stops, whatever its children's frames reach, and has to fade toward each edge that hides content.

It cannot verify which axes the core gives a scroller; scroll one on a device while its content grows for that.
