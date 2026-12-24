# Frame updates check

Run `tests/frame-updates/run.sh` with a C++20 compiler installed.

It runs the actual host loop and scheduler, on a JavaScript engine that has as much as they use:

- React's turn comes in the frame an update is made in, whether by a frame callback, by a promise it settled, by a timer that was due or by the framework's own events;
- a promise that turn settles goes on before the frame is drawn, and between frames in the same wake;
- a frame gives React one task, and the next comes right after it;
- an update made once React had its turn finds that the frame takes no more.

`test:react-runtime` in `source/packages/one-v3` runs One's reconciler through frames in that order: a page that sets state in each animation frame draws a new step in each. Neither can measure how long a frame takes. Run such a page on a device for that.
