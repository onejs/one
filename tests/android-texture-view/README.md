# Android TextureView check

Run `tests/android-texture-view/run.sh` with a JDK installed.

It compiles the actual `PeachTextureView` over small JVM stubs of Android's `TextureView` and `SurfaceTexture`, stops the window of a view that has shown its frame and shows it again: with nothing new drawn, the view has to show its picture.

It cannot verify Android's render thread; trace a device for that.
