# Android shader worker check

Run `tests/android-shader-worker/run.sh` with a C++20 compiler installed.

It compiles the actual `PeachShaderMailbox` and checks what the host thread and the shader worker rely on:

- a frame is queued only once the window has drawn for its vsync, and is drawn before that only where less than half the refresh is left;
- on a simulated phone, from 24 to 240 Hz and whatever the frame callbacks take, each window draw takes the frame before it, and at most one is missed where the display speeds up;
- a view that goes takes no other view's frame with it, and its window is let go before its release runs;
- between two threads no frame is lost.

It cannot verify the GPU or Android's render thread; trace a device for those.
