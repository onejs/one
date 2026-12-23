# Android skin ripple check

Run `tests/android-skin-ripple/run.sh` with a JDK installed.

It compiles the actual `PeachSkinRipple`, `PeachFrameLoop` and `PeachTextureView` over JVM stubs of a window: vsyncs, a traversal its `OnPreDrawListener`s can cancel, and a `PixelCopy` that answers up to four vsyncs late. From a skin change on the window has to show the old skin, then the ripple, then the new one, whether the skin changes once, again before the copy is there, again during the ripple or during an animation, whose frames have to wait for the copy too. Without a copy the new skin has to show at once, and in every case the app's frames go on afterwards.

It cannot verify what the GPU draws or how long a device takes to copy its window; record one for that.
