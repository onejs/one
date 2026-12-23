# Android scroll to top check

Run `tests/android-scroll-to-top/run.sh` with a JDK installed.

It compiles the actual `PeachScrollToTop`, what a press of the selected tab does to its screen, over JVM stubs of the views it walks. The outermost list a screen shows has to go to its top, or the one the screen marks, past a header or a row that scrolls sideways; a hidden list, a list inside it, one on the page beside the shown one and one in tabs inside the screen have to stay where they are.

It cannot verify that Android tells a pressed tab; press one on a device for that.
