# Android frame rate check

Run `tests/android-frame-rate/run.sh` with a JDK installed.

It compiles the actual `PeachWindowRate` over small JVM stubs of Android's window, display and main thread. A window whose app draws at every vsync has to ask once for the display's rate nearest above 120 Hz, or else its highest, and for none a second after the last frame.

It cannot verify the rate a display then runs at; read a trace or `dumpsys SurfaceFlinger` on a device for that.
