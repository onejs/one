# Android TextureView JVM check

Run `tests/android-texture-view/run.sh` with a JDK installed.

The check compiles the actual `PeachTextureView` and runs vsyncs over small JVM stubs of Android's `TextureView` and `SurfaceTexture`: One's frame callback queues a frame, the window's traversal draws, then the posted messages run. It checks that each traversal draws the frame queued in its own vsync and that nothing draws it again, that a hidden view stops and resumes, and that the next traversal draws a frame a shader's worker queued after the last one. The stubs cannot verify Android's render thread, the GPU or the native calls that tell the view of a frame and hand the worker its own; trace a device for those.
