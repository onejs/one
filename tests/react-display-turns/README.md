# React's turns check

Run `tests/react-display-turns/run.sh` with a C++20 compiler installed.

It refuses a phone or desktop host that gives React's scheduler no frame clock. Then it runs the actual host loop and scheduler on a simulated Android main thread, from 24 to 240 Hz, while React renders a transition of 200 ms:

- where a page's frame and a turn of React's fit a refresh, no frame callback waits and no vsync goes without a frame;
- a render under way never holds up a frame from within its callback;
- React gets a turn right after each frame, however long the page's frames take;
- a page that stands still and one the display gives no more frames leave React the time that is free.

React reads the clock after each component there, and asks the scheduler once the time it was told is up. `test:react-runtime` in `source/packages/one-v3` checks that One's reconciler does. Neither can verify the refresh interval Android reports, nor what a frame costs; trace a device for those.
